// Mailbox ping-pong: a driver process and 1 or 3 worker processes form a ring of
// mailboxes (driver -> worker 1 -> ... -> driver). Four phases: 2 processes with
// an unbounded mailbox, 2 with bounded(1), 4 unbounded, 4 bounded(1). Per round the
// driver puts two payloads (a, b); each worker gets a then b, transforms both and puts
// them on. In the bounded phases the second put blocks until the receiver has taken the
// first. One transaction = one round trip; the driver flips `tick` once per round, in
// its own time step.
//
// The network is a Kahn process network: every channel is a FIFO and every process reads
// its inputs in a fixed order, so the checksum does not depend on scheduling.
// Expected value: ref.py (pure Python model of the same dataflow).
`timescale 1ns / 1ps

`ifndef MB_ROUNDS
`define MB_ROUNDS 10000000
`endif

module tb_mailbox;
  typedef mailbox #(bit [31:0]) mbox_t;

  localparam int Q = `MB_ROUNDS;  // rounds per phase

  reg tick = 1'b0;
  bit [31:0] acc = 32'd2166136261;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  function automatic bit [31:0] hop(bit [31:0] v, int j);
    return v * 32'd1664525 + 32'd1013904223 + 32'(j);
  endfunction

  task automatic worker(mbox_t inb, mbox_t outb, int j);
    bit [31:0] a, b;
    repeat (Q) begin
      inb.get(a);
      inb.get(b);
      outb.put(hop(a, j));
      outb.put(hop(b, j));
    end
  endtask

  task automatic driver(mbox_t first, mbox_t back, int phase_id);
    bit [31:0] a, b, y1, y2;
    for (int t = 0; t < Q; t++) begin
      a = ((32'(t) + 32'd1) * 32'd2654435761) ^ (32'(phase_id) << 28);
      b = (a << 3) ^ (a >> 5) ^ 32'(t);
      first.put(a);
      first.put(b);
      back.get(y1);
      back.get(y2);
      acc = (acc ^ y1) * 32'd16777619;
      acc = (acc ^ y2) * 32'd16777619;
      tick = ~tick;
      #1;
    end
  endtask

  task automatic phase(int procs, int bounded, int phase_id);
    mbox_t mb[4];
    foreach (mb[i]) mb[i] = new(bounded);  // 0 = unbounded
    if (procs == 2) begin
      fork
        driver(mb[1], mb[0], phase_id);
        worker(mb[1], mb[0], 1);
      join
    end else begin
      fork
        driver(mb[1], mb[0], phase_id);
        worker(mb[1], mb[2], 1);
        worker(mb[2], mb[3], 2);
        worker(mb[3], mb[0], 3);
      join
    end
  endtask

  initial begin
    phase(2, 0, 0);
    phase(2, 1, 1);
    phase(4, 0, 2);
    phase(4, 1, 3);
    $display("m_mailbox done rounds=%0d acc=%h", 4 * Q, acc);
    $finish;
  end
endmodule
