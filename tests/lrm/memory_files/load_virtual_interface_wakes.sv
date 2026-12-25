// 21.4, 21.4.1, 21.3.4.4, 25.9: a load through a virtual interface wakes what waits on
// that instance, by its name or by a handle, and nothing in another instance. A
// dynamic array of the interface can be loaded too.
interface store_if;
  logic [7:0] mem [0:1] = '{default: 8'hee};
  logic [7:0] d [];
endinterface

module test;
  store_if i1 ();
  store_if i2 ();
  virtual store_if target, watched;
  int by_name = -1, by_handle = -1, other = -1, by_dynamic = -1;
  int fd, code;

  initial begin
    #1;
    @(i2.mem[1]);
    by_name = $time;
  end
  initial begin
    watched = i2;
    #1;
    @(watched.mem[1]);
    by_handle = $time;
  end
  initial begin
    #1;
    @(i1.mem[1]);
    other = $time;
  end
  initial begin
    #1;
    wait (i2.d[1] == 8'h22);
    by_dynamic = $time;
  end

  initial begin
    i2.d = new[2];
    fd = $fopen("memory_files_load_virtual_interface_wakes.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    fd = $fopen("memory_files_load_virtual_interface_wakes.bin", "wb");
    $fwrite(fd, "AB");
    $fclose(fd);
    target = i2;
    #5 $readmemh("memory_files_load_virtual_interface_wakes.txt", target.mem);
    #1 $readmemh("memory_files_load_virtual_interface_wakes.txt", target.d);
    #1;
    $display("dynamic: %h %h", i2.d[0], i2.d[1]);
    $display("woke: name %0d, handle %0d, other instance %0d, dynamic %0d",
             by_name, by_handle, other, by_dynamic);
    fd = $fopen("memory_files_load_virtual_interface_wakes.bin", "rb");
    code = $fread(target.mem, fd);
    $fclose(fd);
    $display("$fread %0d: %h %h, other instance %h %h", code,
             i2.mem[0], i2.mem[1], i1.mem[0], i1.mem[1]);
  end
endmodule
