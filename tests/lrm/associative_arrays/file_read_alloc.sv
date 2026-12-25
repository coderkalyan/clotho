// 21.3.4.2, 21.3.4.4, 7.8.7: $fgets and $fread store what they read into a nonexistent
// element, which is allocated.
module top;
  bit [7:0] g[int][int], r[int];
  int status, fd;
  initial begin
    fd = $fopen("associative_arrays_file_read_alloc.txt", "w");
    $fwrite(fd, "a");
    $fclose(fd);
    fd = $fopen("associative_arrays_file_read_alloc.txt", "r");
    status = $fgets(g[1][2], fd);
    $fclose(fd);
    $display("$fgets %0d num %0d value %h", status, g[1].num(), g[1][2]);
    fd = $fopen("associative_arrays_file_read_alloc.txt", "r");
    status = $fread(r[1], fd);
    $fclose(fd);
    $display("$fread %0d num %0d value %h", status, r.num(), r[1]);
  end
endmodule
