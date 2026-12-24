// 16.14.3: property coverage counts an attempt at most once, however many matches it has.
module top;
  bit clk, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover property (@(posedge clk) a ##[1:3] b) $display("%0d covered", $time);

  initial begin
    tick(1, 0);
    tick(0, 1);
    tick(0, 1);
    tick(0, 1);
    tick(0, 0);
  end
endmodule
