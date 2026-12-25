// 21.4.1, 21.3.4.4, 9.4.3: the elements that $readmemh or $fread creates in an associative
// array wake a wait on its size.
module test;
  byte a [int];
  byte b [int];
  int a_woke = -1, b_woke = -1;
  int fd, code;

  initial begin
    wait (a.num() == 2);
    a_woke = $time;
  end
  initial begin
    wait (b.num() == 3);
    b_woke = $time;
  end

  initial begin
    fd = $fopen("memory_files_assoc_load_wakes_size.txt", "w");
    $fdisplay(fd, "@0 11 22");
    $fclose(fd);
    fd = $fopen("memory_files_assoc_load_wakes_size.bin", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    #5 $readmemh("memory_files_assoc_load_wakes_size.txt", a);
    #2;
    fd = $fopen("memory_files_assoc_load_wakes_size.bin", "rb");
    code = $fread(b, fd);
    $fclose(fd);
    #1 $display("$readmemh at %0d, $fread of %0d at %0d", a_woke, code, b_woke);
  end
endmodule
