// Syntax 21-12: finish_addr may be given only after a start_addr.
module test;
  logic [7:0] mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_finish_without_start.txt", mem, , 3);
    $display("%h", mem[0]);
  end
endmodule
