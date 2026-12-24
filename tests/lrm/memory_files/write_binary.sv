// 21.5: $writememb writes a file that $readmemb reads back, bit for bit.
module test;
  logic [3:0] mem [0:1] = '{4'b0110, 4'b1x0z};
  logic [3:0] back [0:1];
  initial begin
    $writememb("memory_files_write_binary.txt", mem);
    $readmemb("memory_files_write_binary.txt", back);
    for (int i = 0; i <= 1; i++) $display("back[%0d]=%b", i, back[i]);
  end
endmodule
