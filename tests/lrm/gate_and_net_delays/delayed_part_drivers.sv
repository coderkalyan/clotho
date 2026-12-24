// 10.3.3, 28.16, 6.6.5: a delayed driver of part of a net leaves the other bits to their
// own drivers, or to the pull of a tri1 net, or to z; a bit driven by a gate can have a
// second driver too.
module top;
  logic [1:0] a = 2'b01, b = 2'bzz;
  logic c = 0, e = 1'bz;
  tri1 [3:0] t;
  wire [3:0] w;
  assign #5 t[1:0] = a;
  assign t[1:0] = b;
  buf #3 g1(t[2], c);
  assign t[2] = e;
  assign #5 w[1:0] = a;
  assign w[1:0] = b;
  buf #3 g2(w[2], c);
  assign w[2] = e;

  task show;
    $display("%0d tri1=%b wire=%b", $time, t, w);
  endtask

  initial begin
    #99 show;
    #1 a = 2'b10;
    #4 show;
    #2 show;
    #14 c = 1;
    #2 show;
    #2 show;
    #16 b = 2'b01;
    #1 show;
    #19 e = 0;
    #1 show;
    $finish;
  end
endmodule
