// 21.5.3: an associative array to be written shall have an integral index.
module test;
  logic [7:0] mem [string];
  initial begin
    mem["a"] = 8'h11;
    $writememh("memory_files_illegal_string_index_write.txt", mem);
  end
endmodule
