// 21.4.1, 8.9, 9.4.3: an associative property is loaded by a method of its object, which
// wakes a wait on its size; a static one is loaded through the class name.
module test;
  class Store;
    logic [7:0] mem [int];
    static logic [7:0] common [int];
    function void load();
      $readmemh("memory_files_assoc_class_properties.txt", mem);
    endfunction
  endclass

  Store obj;
  int woke = -1;
  int fd;

  initial begin
    #1;
    wait (obj.mem.num() == 2);
    woke = $time;
  end

  initial begin
    fd = $fopen("memory_files_assoc_class_properties.txt", "w");
    $fdisplay(fd, "@1 aa @4 cc");
    $fclose(fd);
    obj = new;
    #3 obj.load();
    #1 $display("method: elements %0d, %h %h, woke at %0d",
                obj.mem.num(), obj.mem[1], obj.mem[4], woke);
    $readmemh("memory_files_assoc_class_properties.txt", Store::common);
    $display("static: elements %0d, %h %h",
             Store::common.num(), Store::common[1], Store::common[4]);
  end
endmodule
