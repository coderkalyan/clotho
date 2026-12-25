// 21.4, 13.5.2, 9.4.2: loading a ref formal wakes what waits on the actual.
module test;
  logic [7:0] mem [0:1] = '{default: 8'h00};
  int fd;

  task automatic load(ref logic [7:0] formal [0:1]);
    $readmemh("memory_files_load_ref_wakes.txt", formal);
  endtask

  initial @(mem[1]) $display("woke at %0d: %h", $time, mem[1]);

  initial begin
    fd = $fopen("memory_files_load_ref_wakes.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    #5 load(mem);
  end
endmodule
