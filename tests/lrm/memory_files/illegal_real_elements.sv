// 21.4.1: the elements are packed data, not real.
module test;
  real mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_real_elements.txt", mem);
    $display("%g", mem[0]);
  end
endmodule
