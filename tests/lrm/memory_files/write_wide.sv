// 21.5: words wider than any machine integer are written whole, with their x
// and z digits.
module test;
  logic [99:0] mem [0:2] = '{100'hf123456789abcdef012345678, 100'h1,
                             100'hz00000000xxxxxxxx1234567z};
  logic [99:0] back [0:2];
  initial begin
    $writememh("memory_files_write_wide.txt", mem);
    $readmemh("memory_files_write_wide.txt", back);
    for (int i = 0; i <= 2; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
