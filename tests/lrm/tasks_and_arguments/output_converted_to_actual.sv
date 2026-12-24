module top;
  int y;
  bit [3:0] z;
  task produce(output byte a, output logic [3:0] b);
    a = -2;
    b = 4'bx101;
  endtask
  initial begin
    produce(y, z);
    $display("%0d %b", y, z);
  end
endmodule
