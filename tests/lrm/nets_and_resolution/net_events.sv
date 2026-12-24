// 6.5, 9.4.2: an event on a net is a change of its resolved value, not a change of a driver.
// Each line has the events so far and the value.
module top;
  logic a, b;
  int n;
  wire w;
  assign w = a;
  assign w = b;
  always @(w) n++;
  initial begin
    a = 1'b1;
    b = 1'bz;
    #1 n = 0;
    b = 1'b1;
    #1 $display("second driver on: %0d %b", n, w);
    a = 1'bz;
    #1 $display("first driver off: %0d %b", n, w);
    b = 1'b0;
    #1 $display("value changes: %0d %b", n, w);
    a = 1'b1;
    #1 $display("drivers conflict: %0d %b", n, w);
  end
endmodule
