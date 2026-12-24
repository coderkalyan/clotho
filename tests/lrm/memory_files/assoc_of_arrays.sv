// 21.4.1, 21.4.3, 7.8.7: in an associative array of arrays, an address creates
// the element and the words after it fill the whole subarray. Loading one
// subarray that does not exist creates it too.
module test;
  logic [7:0] mem [int][0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_of_arrays.txt", "w");
    $fdisplay(fd, "@5 51 52");
    $fdisplay(fd, "@9 91 92");
    $fclose(fd);
    $readmemh("memory_files_assoc_of_arrays.txt", mem);
    $display("whole array: elements %0d", mem.num());
    $display("mem[5]: %h %h", mem[5][0], mem[5][1]);
    $display("mem[9]: %h %h", mem[9][0], mem[9][1]);
    fd = $fopen("memory_files_assoc_of_arrays_row.txt", "w");
    $fdisplay(fd, "71 72");
    $fclose(fd);
    $readmemh("memory_files_assoc_of_arrays_row.txt", mem[7]);
    $display("one subarray: elements %0d", mem.num());
    $display("mem[7]: %h %h", mem[7][0], mem[7][1]);
  end
endmodule
