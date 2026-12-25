// 21.4, 21.4.1, 21.3.4.4, 8.13, 8.9: dynamic, queue and fixed-size properties are loaded
// through a handle of a derived class, a static one through the class name.
module test;
  class Store;
    logic [7:0] d [];
    logic [7:0] q [$];
    logic [7:0] f [0:1];
    static logic [7:0] s [0:1];
    function new();
      d = new[2];
      q = '{8'hee, 8'hee};
    endfunction
  endclass

  class Special extends Store;
  endclass

  Special obj;
  int fd, code;
  initial begin
    fd = $fopen("memory_files_load_class_property_kinds.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    fd = $fopen("memory_files_load_class_property_kinds.bin", "wb");
    $fwrite(fd, "AB");
    $fclose(fd);
    obj = new;
    $readmemh("memory_files_load_class_property_kinds.txt", obj.d);
    $display("dynamic: %h %h", obj.d[0], obj.d[1]);
    $readmemh("memory_files_load_class_property_kinds.txt", obj.q);
    $display("queue: %h %h", obj.q[0], obj.q[1]);
    $readmemh("memory_files_load_class_property_kinds.txt", obj.f);
    $display("fixed: %h %h", obj.f[0], obj.f[1]);
    $readmemh("memory_files_load_class_property_kinds.txt", Store::s);
    $display("static: %h %h", obj.s[0], obj.s[1]);
    fd = $fopen("memory_files_load_class_property_kinds.bin", "rb");
    code = $fread(obj.d, fd);
    $fclose(fd);
    $display("$fread %0d: %h %h", code, obj.d[0], obj.d[1]);
  end
endmodule
