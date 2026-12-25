// 21.5.1, 21.4.1: a word with several packed dimensions is written as one
// number.
module test;
  logic [0:1][7:0] mem [0:1] = '{16'h1234, 16'h5678};
  logic [15:0] back [0:1];
  initial begin
    $writememh("memory_files_write_packed_dimensions.txt", mem);
    $readmemh("memory_files_write_packed_dimensions.txt", back);
    for (int i = 0; i <= 1; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
