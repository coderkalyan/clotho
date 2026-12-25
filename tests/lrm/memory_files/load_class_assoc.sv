// 21.4.1: an associative array that is a class property gets its new elements
// in the object it belongs to.
module test;
  class Store;
    logic [7:0] mem [int];
  endclass

  Store loaded, untouched;
  int fd;
  initial begin
    fd = $fopen("memory_files_load_class_assoc.txt", "w");
    $fdisplay(fd, "@5 55 @9 99");
    $fclose(fd);
    loaded = new;
    untouched = new;
    $readmemh("memory_files_load_class_assoc.txt", loaded.mem);
    $display("loaded: elements %0d, %h %h", loaded.mem.num(), loaded.mem[5], loaded.mem[9]);
    $display("untouched: elements %0d", untouched.mem.num());
  end
endmodule
