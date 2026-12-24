// 21.3.4.4: a memory that is a member of an unpacked structure is loaded as a
// memory, from its lowest address.
module top;
  typedef struct { logic [7:0] tag; logic [7:0] m [1:0]; } rec_t;
  integer fd, code;
  rec_t r;
  initial begin
    fd = $fopen("file_input_fread_struct_memory.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    fd = $fopen("file_input_fread_struct_memory.txt", "rb");
    code = $fread(r, fd);
    $display("%0d %c %c %c", code, r.tag, r.m[0], r.m[1]);
    $fclose(fd);
  end
endmodule
