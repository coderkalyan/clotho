// Syntax 21-12: memory_name is not optional.
module test;
  logic [7:0] mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_no_memory.txt");
    $display("%h", mem[0]);
  end
endmodule
