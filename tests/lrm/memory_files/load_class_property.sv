// 21.4: an array that is a class property is loaded in the object it belongs
// to, in a method and through a handle.
module test;
  class Store;
    logic [7:0] mem [0:1];
    function new();
      mem = '{default: 8'hee};
    endfunction
    function void load();
      $readmemh("memory_files_load_class_property.txt", mem);
    endfunction
  endclass

  Store in_method, by_handle, untouched;
  int fd;
  initial begin
    fd = $fopen("memory_files_load_class_property.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    in_method = new;
    by_handle = new;
    untouched = new;
    in_method.load();
    $display("in a method: %h %h", in_method.mem[0], in_method.mem[1]);
    $display("other object: %h %h", by_handle.mem[0], by_handle.mem[1]);
    $readmemh("memory_files_load_class_property.txt", by_handle.mem);
    $display("by a handle: %h %h", by_handle.mem[0], by_handle.mem[1]);
    $display("other object: %h %h", untouched.mem[0], untouched.mem[1]);
  end
endmodule
