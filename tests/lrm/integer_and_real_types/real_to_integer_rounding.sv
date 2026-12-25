// 6.12.1: a real converts to the nearest integer, and a tie goes away from zero.
module top;
  task automatic show(real r);
    int i;
    i = r;
    $display("%.2f -> %0d", r, i);
  endtask
  initial begin
    show(35.7);
    show(35.5);
    show(35.2);
    show(1.5);
    show(2.5);
    show(0.5);
    show(-0.25);
    show(-0.5);
    show(-1.5);
    show(-2.5);
    show(-35.7);
  end
endmodule
