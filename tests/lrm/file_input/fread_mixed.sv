// 21.3.4.4: binary and formatted reads of one file can be freely mixed; each
// goes on where the other stopped.
module top;
  integer fd, code, n;
  logic [15:0] v;
  string s;
  initial begin
    fd = $fopen("file_input_fread_mixed.txt", "wb");
    $fwrite(fd, "12ABCD 34");
    $fclose(fd);
    fd = $fopen("file_input_fread_mixed.txt", "rb");
    code = $fscanf(fd, "%d", n); $display("fscanf %0d", n);
    code = $fread(v, fd);        $display("fread %s", v);
    code = $fscanf(fd, "%s", s); $display("fscanf %s", s);
    code = $fgets(s, fd);        $display("fgets [%s]", s);
    $fclose(fd);
  end
endmodule
