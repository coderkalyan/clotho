// 21.4, 21.5: with a start address alone, the words from it up to the highest
// address are written.
module test;
  logic [7:0] mem [0:4] = '{8'h00, 8'h11, 8'h22, 8'h33, 8'h44};
  logic [7:0] back [0:1];
  initial begin
    $writememh("memory_files_write_start_only.txt", mem, 3);
    $readmemh("memory_files_write_start_only.txt", back);
    for (int i = 0; i <= 1; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
