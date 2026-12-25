// 21.4, 21.5: a start address above the finish address puts the words in the
// file in descending order of address. The last words of back would show any
// others.
module test;
  logic [7:0] mem [0:4] = '{8'h00, 8'h11, 8'h22, 8'h33, 8'h44};
  logic [7:0] back [0:4] = '{default: 8'hee};
  initial begin
    $writememh("memory_files_write_start_above_finish.txt", mem, 3, 1);
    $readmemh("memory_files_write_start_above_finish.txt", back);
    for (int i = 0; i <= 4; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
