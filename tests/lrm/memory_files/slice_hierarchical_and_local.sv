// 21.4, 23.6: a slice of a memory in another instance, and of one declared in a block.
module store;
  logic [7:0] mem [0:3] = '{default: 8'hee};
endmodule

module test;
  store u ();
  int fd;
  initial begin
    static logic [7:0] here [0:3] = '{default: 8'hee};
    fd = $fopen("memory_files_slice_hierarchical_and_local.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_slice_hierarchical_and_local.txt", u.mem[1:2]);
    $readmemh("memory_files_slice_hierarchical_and_local.txt", here[2:3]);
    $display("instance: %h %h %h %h", u.mem[0], u.mem[1], u.mem[2], u.mem[3]);
    $display("block: %h %h %h %h", here[0], here[1], here[2], here[3]);
  end
endmodule
