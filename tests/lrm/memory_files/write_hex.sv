// 21.5: $writememh writes a file that $readmemh reads back, x and z digits
// included.
module test;
  logic [7:0] mem [0:3] = '{8'h1f, 8'hx3, 8'h5z, 8'h0a};
  logic [7:0] back [0:3];
  initial begin
    $writememh("memory_files_write_hex.txt", mem);
    $readmemh("memory_files_write_hex.txt", back);
    for (int i = 0; i <= 3; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
