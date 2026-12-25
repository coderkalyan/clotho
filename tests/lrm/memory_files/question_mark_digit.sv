// 21.4: only x, z and the underscore are allowed besides the digits, so ? is
// an error that ends the load, although source text takes it for z.
module test;
  logic [7:0] mem [0:2] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_question_mark_digit.txt", "w");
    $fdisplay(fd, "11 1? 33");
    $fclose(fd);
    $readmemh("memory_files_question_mark_digit.txt", mem);
    $display("before the bad number: %h", mem[0]);
    $display("after the bad number: %h", mem[2]);
  end
endmodule
