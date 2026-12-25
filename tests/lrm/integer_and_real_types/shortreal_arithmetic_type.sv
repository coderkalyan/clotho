// 11.3.1, 11.8.2, 11.4.11: an operation on shortreals gives a shortreal, and one
// with a real gives a real. An int beside a shortreal is rounded to shortreal
// first: 16777217 becomes 16777216.
module top;
  shortreal s, t;
  int       i;
  logic     sel;
  real      r;
  initial begin
    s = 16777216.0;
    t = 0.25;
    r = s + t;
    $display("shortreal + shortreal %.2f", r);
    r = s + 0.25;
    $display("shortreal + real %.2f", r);
    i = 16777217;
    t = 1.0;
    r = i + t;
    $display("int + shortreal %.2f", r);
    sel = 1'b1;
    r = sel ? i : t;
    $display("int chosen beside shortreal %.2f", r);
  end
endmodule
