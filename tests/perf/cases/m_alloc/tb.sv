// Object allocation churn. Each iteration (one transaction; `tick` flipped, then #1)
// allocates 4 objects: a 2-element garbage cycle of Small objects (t1 <-> t2), a Medium
// object m (id, 32-int array, handles to a Small and to the previous iteration's Medium)
// and the Small a that m owns (a.owner == m, a cycle). m replaces slot i % R of a ring of
// R = 64 live Mediums; the evicted Medium, its Small and the cycle t1/t2 become garbage.
// Eviction clears the evicted object's peer, so the live set is the ring plus at most one
// evicted object still referenced by the oldest ring entry's peer.
//
// Checks inside the run: every 256th iteration every ring slot is verified (id, owner
// cycle, Small id, array element); `bad` counts failures. Final checksum: a traversal of
// the ring (id, data[0], data[31], s.id, peer id or a sentinel). Expected values: ref.py,
// which models the same object graph; nothing depends on when or whether anything is
// collected.
`timescale 1ns / 1ps

`ifndef AL_ITERS
`define AL_ITERS 30000000
`endif

package alloc_pkg;
  typedef class Medium;

  class Small;
    int id;
    int val;
    Medium owner;
    Small next;
    function new(int id);
      this.id = id;
      val = id * 3;
    endfunction
  endclass

  class Medium;
    int id;
    int data[32];
    Small s;
    Medium peer;
    function new(int id);
      this.id = id;
      data[0] = id;
      data[31] = id * 3;
    endfunction
  endclass
endpackage

module tb_alloc;
  import alloc_pkg::*;

  localparam int N = `AL_ITERS;
  localparam int R = 64;

  reg tick = 1'b0;
  Medium keep[R];
  int bad = 0;
  longint allocs = 0;
  bit [31:0] cs = 32'd0;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  task automatic verify(int i);
    for (int j = 0; j < R; j++) begin
      if (i - j >= 0) begin
        int e = i - ((i - j) % R);  // newest iteration <= i that wrote slot j
        Medium m = keep[j];
        if (m == null) bad++;
        else begin
          if (m.id != e) bad++;
          if (m.s == null || m.s.owner != m || m.s.id != 2 * e + 1) bad++;
          if (m.data[31] != 3 * e || m.data[15] != 0) bad++;
        end
      end
    end
  endtask

  task automatic step(int i);
    Small t1, t2, a;
    Medium m, old;
    t1 = new(i);
    t2 = new(i + 1);
    t1.next = t2;
    t2.next = t1;
    m = new(i);
    a = new(2 * i + 1);
    a.owner = m;
    m.s = a;
    m.peer = keep[(i + R - 1) % R];
    old = keep[i % R];
    if (old != null) old.peer = null;
    keep[i % R] = m;
    allocs += 4;
    if (t1.next.next != t1 || t2.val != 3 * (i + 1)) bad++;
    if (i % 256 == 255) verify(i);
  endtask

  task automatic fold(Medium m);
    if (m != null) begin
      cs = cs * 32'd31 + 32'(m.id);
      cs = cs * 32'd31 + 32'(m.data[0]);
      cs = cs * 32'd31 + 32'(m.data[31]);
      cs = cs * 32'd31 + 32'(m.s.id);
      if (m.peer != null) cs = cs * 32'd31 + 32'(m.peer.id) + 32'd7;
      else cs = cs * 32'd31 + 32'd5;
    end
  endtask

  initial begin
    for (int i = 0; i < N; i++) begin
      step(i);
      tick = ~tick;
      #1;
    end
    for (int j = 0; j < R; j++) fold(keep[j]);
    $display("m_alloc done iters=%0d allocs=%0d bad=%0d cs=%h", N, allocs, bad, cs);
    $finish;
  end
endmodule
