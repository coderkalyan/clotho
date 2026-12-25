// 16.4, 16.4.1: values of every type are captured when the report is queued. The actuals
// are automatic; they change, and their process ends, before the report matures.
module top;
  typedef struct { int a; byte b; } pair_t;
  function automatic void show(string s, real r, bit [99:0] v, pair_t p, int q [$]);
    $display("string: %s", s);
    $display("real: %0.2f", r);
    $display("100-bit vector: %h", v);
    $display("struct: %0d %0d", p.a, p.b);
    $display("queue: size %0d, %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endfunction
  initial begin
    #1;
    fork
      begin
        automatic string s = "old";
        automatic real r = 1.25;
        automatic bit [99:0] v = 100'h123456789_98765432_13579246;
        automatic pair_t p = '{11, 22};
        automatic int q [$] = '{1, 2, 3};
        a1: assert #0 (0) else show(s, r, v, p, q);
        s = "new";
        r = 2.5;
        v = 0;
        p.a = 33;
        p.b = 44;
        q[0] = 9;
        q.push_back(4);
      end
    join
    #1 $finish;
  end
endmodule
