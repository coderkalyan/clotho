// 24.3.1, 4.4.2.7: a program thread that waits in a class method resumes in the
// Reactive region, and #0 there resumes from Re-Inactive: after the program's
// other processes, and before the design process that the thread woke.
module top;
  bit clk, r;
  int q = 0;
  p u();
  initial #5 clk = 1;
  always @(posedge clk) q <= 7;
  always @(posedge r) $display("design process");
endmodule

program p;
  int n1 = 0, n2 = 0;
  class Driver;
    task run();
      @(posedge top.clk);
      $display("after the edge q=%0d", top.q);
      top.r = 1;
      #0 $display("after #0 n1=%0d n2=%0d", n1, n2);
    endtask
  endclass
  Driver d;
  initial @(posedge top.clk) n1 = 1;
  initial begin
    d = new;
    d.run();
    #5;
  end
  initial @(posedge top.clk) n2 = 1;
endprogram
