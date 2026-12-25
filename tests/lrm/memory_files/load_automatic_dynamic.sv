// 21.4.1, 21.3.4.4: a dynamic array local to an automatic task can be loaded, by
// $readmemh and by $fread.
module test;
  int fd, code;

  task automatic load();
    logic [7:0] d [];
    d = new[3];
    $readmemh("memory_files_load_automatic_dynamic.txt", d);
    $display("$readmemh: %h %h %h", d[0], d[1], d[2]);
    fd = $fopen("memory_files_load_automatic_dynamic.bin", "rb");
    code = $fread(d, fd);
    $fclose(fd);
    $display("$fread: %0d, %h %h %h", code, d[0], d[1], d[2]);
  endtask

  initial begin
    fd = $fopen("memory_files_load_automatic_dynamic.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    fd = $fopen("memory_files_load_automatic_dynamic.bin", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    load();
  end
endmodule
