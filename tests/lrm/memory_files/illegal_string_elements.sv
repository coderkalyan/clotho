// 21.4.1: the elements are packed data, not strings.
module test;
  string mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_string_elements.txt", mem);
    $display("%s", mem[0]);
  end
endmodule
