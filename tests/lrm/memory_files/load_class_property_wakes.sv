// 21.4, 21.4.1, 9.4.2, 9.4.3: loading a property wakes what waits on one of its elements,
// in an object and in a static property.
module test;
  class Store;
    logic [7:0] d [];
    static logic [7:0] s [0:1];
    function new();
      d = new[2];
    endfunction
  endclass

  Store obj;
  int fd;

  initial begin
    #1;
    wait (obj.d[1] == 8'h22);
    $display("dynamic property at %0d", $time);
  end
  initial begin
    #1;
    @(Store::s[1]);
    $display("static property at %0d", $time);
  end

  initial begin
    fd = $fopen("memory_files_load_class_property_wakes.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    obj = new;
    #5 $readmemh("memory_files_load_class_property_wakes.txt", obj.d);
    #2 $readmemh("memory_files_load_class_property_wakes.txt", Store::s);
  end
endmodule
