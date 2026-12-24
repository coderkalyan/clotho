// 7.9.1: num() and size() count entries, whatever their indices.
module top;
  int imem[int];
  initial begin
    $display("empty %0d %0d", imem.num(), imem.size());
    imem[3] = 1;
    imem[16'hffff] = 2;
    imem[4'b1000] = 3;
    imem[3] = 4;
    $display("%0d entries", imem.num);
    $display("size %0d", imem.size());
  end
endmodule
