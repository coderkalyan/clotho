// 21.4: memory_name is an unpacked array, not a packed variable.
module test;
  logic [7:0] word;
  initial begin
    $readmemh("memory_files_illegal_packed_variable.txt", word);
    $display("%h", word);
  end
endmodule
