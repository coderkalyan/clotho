// 21.4, 23.6: a hierarchical name loads the memory of that instance only.
module store;
  logic [7:0] mem [0:1] = '{default: 8'hee};
endmodule

module test;
  store u1 ();
  store u2 ();
  int fd;
  initial begin
    fd = $fopen("memory_files_load_hierarchical.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_load_hierarchical.txt", u2.mem);
    $display("u1: %h %h", u1.mem[0], u1.mem[1]);
    $display("u2: %h %h", u2.mem[0], u2.mem[1]);
  end
endmodule
