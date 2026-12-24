// 10.3, 10.3.3: a delayed continuous assignment to a variable of any type shows the old
// value until the delay has passed, and drops a pulse shorter than the delay.
module top;
  typedef struct { int n; logic [3:0] b; } rec_t;
  real rs = 1.5, r;
  string ss = "old", s;
  rec_t ps = '{1, 4'h1}, p;
  logic [3:0] es = 4'h1;
  logic [3:0] m [0:1];
  assign #5 r = rs;
  assign #5 s = ss;
  assign #5 p = ps;
  assign #5 m[1] = es;

  task show;
    $display("%0d real: %.1f", $time, r);
    $display("%0d string: %s", $time, s);
    $display("%0d structure: %0d %h", $time, p.n, p.b);
    $display("%0d element: %h", $time, m[1]);
  endtask

  task new_values;
    rs = 2.5; ss = "new"; ps = '{2, 4'h2}; es = 4'h2;
  endtask

  task old_values;
    rs = 1.5; ss = "old"; ps = '{1, 4'h1}; es = 4'h1;
  endtask

  initial begin
    #100 new_values;
    #4 show;
    #2 show;
    #14 old_values;
    #2 new_values;
    #4 show;
    $finish;
  end
endmodule
