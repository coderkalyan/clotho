// 21.4: with the start address above the finish address, a file address below
// the finish address is outside the range: an error that ends the load.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_below_range.txt", "w");
    $fdisplay(fd, "55 @1 11 @3 33");
    $fclose(fd);
    $readmemh("memory_files_file_address_below_range.txt", mem, 5, 2);
    $display("before the bad address: %h", mem[5]);
    $display("at the bad address: %h", mem[1]);
    $display("after the bad address: %h", mem[3]);
  end
endmodule
