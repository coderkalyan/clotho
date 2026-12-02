// m_assoc: associative arrays, dynamic arrays and a queue under churn (tier 1 micro).
//
// Per transaction (see ref.py for the exact definition): one int-keyed insert, lookup and
// conditional delete (key space 1024), one string-keyed insert, lookup and conditional
// delete (256 pre-built keys), a dynamic-array element write and read with a periodic
// `new[n](old)` resize and an occasional fresh `new[n]`, and a queue push_back /
// pop_front with occasional insert and delete. Everything folds into a 32-bit checksum.
// Unit of work: one transaction; `tick` flips once per transaction, each flip in its own
// time step. Expected final line: ref.py.
module top;
  localparam int TXNS = 12000000;
  localparam bit [31:0] SEED = 32'h1B873593;

  reg tick = 1'b0;

`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));
`endif

  bit [31:0] aa_i[int];
  bit [31:0] aa_s[string];
  bit [31:0] dyn[];
  bit [31:0] q[$];
  string names[256];

  bit [31:0] x = SEED;
  bit [31:0] acc = 32'd0;
  bit [31:0] tmp;
  bit [31:0] sum_i, sum_s, sum_q;
  int ki, ks, ks2, kd, n;

  initial begin
    for (int i = 0; i < 256; i++) names[i] = $sformatf("key_%0d", i);
    dyn = new[16];
    for (int t = 0; t < TXNS; t++) begin
      x ^= x << 13;
      x ^= x >> 17;
      x ^= x << 5;
      ki  = x & 1023;
      ks  = (x >> 10) & 255;
      kd  = (x >> 18) & 1023;
      ks2 = (ks + 17) & 255;

      aa_i[ki] = x ^ t;
      if (aa_i.exists(kd)) acc = acc * 31 + aa_i[kd];
      else acc = acc * 31 + 32'hFFFF;
      aa_s[names[ks]] = t;
      if (aa_s.exists(names[ks2])) acc = acc ^ aa_s[names[ks2]];
      else acc = acc ^ 32'h5555;
      if (x[29:28] == 2'd0) aa_i.delete(kd);
      if (x[31:30] == 2'd0) aa_s.delete(names[ks2]);

      n = dyn.size();
      dyn[t%n] = x;
      acc = acc + dyn[(7*t)%n];
      if ((t & 255) == 255) dyn = new[16 + (t >> 8) % 48];
      else if ((t & 15) == 15) dyn = new[16 + (t >> 4) % 48](dyn);

      q.push_back(x);
      if (q.size() > 64) begin
        tmp = q.pop_front();
        acc = acc * 3 + tmp;
      end
      if (x[4:0] == 5'd1) q.insert(1, x ^ t);
      if (x[9:5] == 5'd2 && q.size() > 2) q.delete((x >> 10) % q.size());

      tick = ~tick;
      #1;
    end

    sum_i = 32'd0;
    sum_s = 32'd0;
    sum_q = 32'd0;
    foreach (aa_i[k]) sum_i += aa_i[k];
    foreach (aa_s[k]) sum_s += aa_s[k];
    foreach (q[i]) sum_q += q[i];
    $display("m_assoc txns=%0d acc=%08x ai=%0d as=%0d dyn=%0d q=%0d sum=%08x %08x %08x",
             TXNS, acc, aa_i.size(), aa_s.size(), dyn.size(), q.size(), sum_i, sum_s, sum_q);
    $finish;
  end
endmodule
