// An update released by an event precedes that of a plain assignment executed after the event.
// Ruling on 4.6 b), 10.4.2 and 15.5.1: the update is created when the event occurs. The text
// leaves this open.
module releaser;
  event e;
  int x = 0;
  initial begin
    x <= @e 1;
    -> e;
    x <= 2;
  end
endmodule
module t;
  typedef struct { int x, y; } S;
  event e, e2;
  bit clk = 0;
  int a = 0, b = 0, c = 0, d = 0, i = 1;
  int m [0:1] = '{0, 0};
  real r = 0.0;
  logic [7:0] v = 8'h00;
  logic [3:0] p = 4'h0, q = 4'h0;
  S s = '{0, 0};
  releaser u0 ();
  releaser u1 ();
  task write_d();
    d <= 2;
  endtask
  initial begin
    a <= @e 1;
    -> e;
    a <= 2;

    b <= @(posedge clk) 1;
    clk = 1;
    b <= 2;

    r <= @e 1.5;
    -> e;
    r <= 2.5;

    d <= @e 1;
    -> e;
    write_d();

    v[5:2] <= @e 4'hf;
    -> e;
    v[3:0] <= 4'h0;

    m[i] <= @e 1;
    -> e;
    m[1] <= 2;

    s.y <= @e 1;
    -> e;
    s <= '{2, 3};

    {p, q} <= @e 8'h12;
    -> e;
    q <= 4'h3;

    c <= repeat (2) @e2 1;
    -> e2;
    #1 -> e2;
    c <= 2;

    #1 $display("named event %0d", a);
    $display("edge %0d", b);
    $display("repeat %0d", c);
    $display("real %0.2f", r);
    $display("write in a task %0d", d);
    $display("part-selects %h", v);
    $display("element %0d", m[1]);
    $display("member %0d %0d", s.x, s.y);
    $display("concatenation %h %h", p, q);
    $display("instances %0d %0d", u0.x, u1.x);
  end
endmodule
