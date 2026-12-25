// 21.4, 25.9: an array reached through a virtual interface is loaded in the
// instance that the variable refers to.
interface store_if;
  logic [7:0] mem [0:1] = '{default: 8'hee};
endinterface

module test;
  store_if i1 ();
  store_if i2 ();
  virtual store_if vif;
  int fd;
  initial begin
    fd = $fopen("memory_files_load_virtual_interface.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    vif = i2;
    $readmemh("memory_files_load_virtual_interface.txt", vif.mem);
    $display("i1: %h %h", i1.mem[0], i1.mem[1]);
    $display("i2: %h %h", i2.mem[0], i2.mem[1]);
  end
endmodule
