// 21.4, 13.5.2: loading a ref formal loads the actual.
module test;
  logic [7:0] mem [0:1] = '{default: 8'hee};
  int fd;

  task automatic load(ref logic [7:0] formal [0:1]);
    $readmemh("memory_files_load_ref_formal.txt", formal);
  endtask

  initial begin
    fd = $fopen("memory_files_load_ref_formal.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    load(mem);
    $display("%h %h", mem[0], mem[1]);
  end
endmodule
