// Syntax 21-12: nothing follows finish_addr.
module test;
  logic [7:0] mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_extra_argument.txt", mem, 0, 3, 1);
    $display("%h", mem[0]);
  end
endmodule
