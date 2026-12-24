// 21.4.1: an associative array to be loaded shall have an integral index.
module test;
  logic [7:0] mem [string];
  initial begin
    $readmemh("memory_files_illegal_string_index_read.txt", mem);
    $display("%0d", mem.num());
  end
endmodule
