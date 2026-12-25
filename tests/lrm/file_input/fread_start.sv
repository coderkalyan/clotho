// 21.3.4.4: start is an address of the memory, not an offset into it, and loading
// goes from there toward the highest address, where it ends.
module top;
  integer fd, code, i;
  logic [7:0] up [10:20];
  logic [7:0] down [20:10];
  initial begin
    fd = $fopen("file_input_fread_start.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    for (i = 10; i <= 20; i = i + 1) begin
      up[i] = ".";
      down[i] = ".";
    end

    fd = $fopen("file_input_fread_start.txt", "rb");
    code = $fread(up, fd, 12);
    $write("up %0d ", code);
    for (i = 10; i <= 20; i = i + 1) $write("%c", up[i]);
    $write("\n");

    code = $rewind(fd);
    code = $fread(down, fd, 12);
    $write("down %0d ", code);
    for (i = 10; i <= 20; i = i + 1) $write("%c", down[i]);
    $write("\n");

    code = $rewind(fd);
    code = $fread(up, fd, 19);
    $write("up %0d ", code);
    for (i = 10; i <= 20; i = i + 1) $write("%c", up[i]);
    $write("\n");
    $fclose(fd);
  end
endmodule
