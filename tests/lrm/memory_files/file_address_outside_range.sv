// 21.4: a file address outside the range of the task's arguments is an error
// that ends the load, even where the memory has that address. The words
// loaded before it stay.
module test;
  logic [7:0] mem [0:15] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_outside_range.txt", "w");
    $fdisplay(fd, "11 22 @9 99 @4 44");
    $fclose(fd);
    $readmemh("memory_files_file_address_outside_range.txt", mem, 2, 5);
    $display("before the bad address: %h %h", mem[2], mem[3]);
    $display("at the bad address: %h", mem[9]);
    $display("after the bad address: %h", mem[4]);
  end
endmodule
