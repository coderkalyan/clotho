// 23.3.3.2, 4.9.4, 10.4.2: a delayed nonblocking assignment outside takes its value
// when it is executed and writes it when its delay ends. What an instance writes
// through its ref port in between stands until then, and what it writes later
// starts from the new value. The two delays end at different times.
module add(ref logic [7:0] r, input go, input [7:0] step);
  always @(posedge go) r = r + step;
endmodule

module top;
  logic [7:0] a = 8'h01, b = 8'h02;
  logic go = 1'b0;
  add c0(a, go, 8'h01);
  add c1(b, go, 8'h02);

  initial begin
    #1 a <= #3 a + 8'h1f;
    b <= #5 b + 8'h3e;
    #1 go = 1'b1;
    #1 $display("time 3, both pending: ports %h %h outside %h %h", c0.r, c1.r, a, b);
    go = 1'b0;
    #2 $display("time 5, first written: ports %h %h outside %h %h", c0.r, c1.r, a, b);
    #2 go = 1'b1;
    #1 $display("time 8, added to both: ports %h %h outside %h %h", c0.r, c1.r, a, b);
  end
endmodule
