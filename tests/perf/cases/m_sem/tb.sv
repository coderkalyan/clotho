// Semaphore get/put among 4 processes.
//
// Phase 1 (fixed order by construction): a token ring. Process i waits on its own
// semaphore ring[i], mixes (i, round) into an order-dependent hash, then puts a key on
// ring[(i+1)%4]. Exactly one key exists, so the grant order is 0,1,2,3,0,1,... whatever
// the scheduler does. One transaction = one token pass; the holder flips `tick` in its own
// time step (#1) before passing the token on.
//
// Phase 2 (contention): all 4 processes race for one single-key semaphore R2 times each.
// The grant order among the waiters is not fixed by the design (which process queues
// first at time 0 is unspecified), so the checked values are order independent: a
// commutative sum over (process, round), the acquisition count, and the maximum number of
// processes inside the critical section (1 for a one-key semaphore). One transaction =
// one critical section, each holding the semaphore across a #1 that follows the tick flip.
//
// Expected values: ref.py (pure Python).
`timescale 1ns / 1ps

`ifndef SEM_R1
`define SEM_R1 20000000
`endif
`ifndef SEM_R2
`define SEM_R2 20000000
`endif

module tb_sem;
  localparam int N = 4;
  localparam int R1 = `SEM_R1;  // token laps (N passes per lap)
  localparam int R2 = `SEM_R2;  // critical sections per process

  reg tick = 1'b0;
  semaphore ring[N];
  semaphore mtx;
  bit [31:0] acc1 = 32'd2166136261;
  bit [31:0] sum2 = 32'd0;
  int n2 = 0;
  int occ = 0;
  int maxin = 0;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  task automatic ring_proc(int id);
    for (int r = 0; r < R1; r++) begin
      ring[id].get(1);
      acc1 = (acc1 ^ 32'(id + 1 + 16 * (r & 15))) * 32'd16777619;
      tick = ~tick;
      #1;
      ring[(id + 1) % N].put(1);
    end
  endtask

  task automatic race_proc(int id);
    for (int r = 0; r < R2; r++) begin
      mtx.get(1);
      occ++;
      if (occ > maxin) maxin = occ;
      tick = ~tick;
      #1;
      sum2 += 32'(id + 1) * 32'(r + 1);
      n2++;
      occ--;
      mtx.put(1);
    end
  endtask

  initial begin
    foreach (ring[i]) ring[i] = new(0);
    ring[0].put(1);
    fork
      ring_proc(0);
      ring_proc(1);
      ring_proc(2);
      ring_proc(3);
    join

    mtx = new(1);
    fork
      race_proc(0);
      race_proc(1);
      race_proc(2);
      race_proc(3);
    join

    $display("m_sem done passes=%0d acc1=%h sections=%0d sum2=%h maxin=%0d", N * R1, acc1, n2,
             sum2, maxin);
    $finish;
  end
endmodule
