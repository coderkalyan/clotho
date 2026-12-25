// 21.5: a word whose width is not a multiple of four keeps its top bit in a
// hexadecimal file.
module test;
  logic [4:0] mem [0:1] = '{5'b11010, 5'b00101};
  logic [4:0] back [0:1];
  initial begin
    $writememh("memory_files_write_partial_top_digit.txt", mem);
    $readmemh("memory_files_write_partial_top_digit.txt", back);
    for (int i = 0; i <= 1; i++) $display("back[%0d]=%b", i, back[i]);
  end
endmodule
