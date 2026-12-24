// 21.4.3: a multidimensional array is written in row-major order, each
// dimension from its low to its high address. Reading the file into an array
// of one dimension shows the order.
module test;
  logic [7:0] mem [1:0][5:3];
  logic [7:0] back [0:5];
  initial begin
    for (int i = 0; i <= 1; i++)
      for (int j = 3; j <= 5; j++) mem[i][j] = 8'(16 * i + j);
    $writememh("memory_files_write_multi.txt", mem);
    $readmemh("memory_files_write_multi.txt", back);
    for (int i = 0; i <= 5; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
