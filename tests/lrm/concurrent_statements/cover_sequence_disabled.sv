// 16.14.3: matches completed before the disable condition occurs count; later ones of that attempt do not.
module top;
  bit clk, rst, a, b;

  task tick(bit vrst, bit va, bit vb);
    rst = vrst; a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover sequence (@(posedge clk) disable iff (rst) a ##[1:3] b)
    $display("%0d matched", $time);

  initial begin
    tick(0, 1, 0);
    tick(0, 0, 1);  // counted
    tick(1, 0, 1);  // the attempt of tick 1 is disabled
    tick(0, 0, 1);  // and does not resume
  end
endmodule
