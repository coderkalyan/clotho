// 24.3.1: a program's initial procedure runs in the Reactive region, after the
// design's Active, Inactive and NBA events of the same time slot.
module top;
  int a = 0, b = 0, c = 0;
  p u();
  initial begin
    a = 1;
    b <= 2;
    #0 c = 3;
  end
endmodule

program p;
  initial $display("a=%0d b=%0d c=%0d", top.a, top.b, top.c);
endprogram
