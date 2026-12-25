// 21.4.1, 25.9: an associative array reached through a virtual interface gets its new
// elements in the instance that the variable refers to.
interface store_if;
  logic [7:0] mem [int];
endinterface

module test;
  store_if i1 ();
  store_if i2 ();
  virtual store_if vif;
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_virtual_interface.txt", "w");
    $fdisplay(fd, "@1 aa @4 cc");
    $fclose(fd);
    vif = i2;
    $readmemh("memory_files_assoc_virtual_interface.txt", vif.mem);
    $display("i1: elements %0d", i1.mem.num());
    $display("i2: elements %0d, %h %h", i2.mem.num(), i2.mem[1], i2.mem[4]);
  end
endmodule
