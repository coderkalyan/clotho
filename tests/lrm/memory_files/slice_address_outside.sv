// 21.4: a start or finish above the bounds of a slice is an error, even where the array
// has that address, and nothing is loaded; for ascending, descending and dynamic arrays.
module test;
  logic [7:0] up [0:7] = '{default: 8'hee};
  logic [7:0] down [7:0] = '{default: 8'hee};
  logic [7:0] d [];
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_address_outside.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    d = new[8];
    foreach (d[i]) d[i] = 8'hee;
    $readmemh("memory_files_slice_address_outside.txt", up[2:5], 5, 6);
    $display("finish: %h %h %h %h %h %h", up[2], up[3], up[4], up[5], up[6], up[7]);
    $readmemh("memory_files_slice_address_outside.txt", up[2:5], 6);
    $display("start: %h %h %h %h %h %h", up[2], up[3], up[4], up[5], up[6], up[7]);
    $readmemh("memory_files_slice_address_outside.txt", down[5:2], 6);
    $display("descending: %h %h %h %h %h %h",
             down[2], down[3], down[4], down[5], down[6], down[7]);
    $readmemh("memory_files_slice_address_outside.txt", d[2:5], 5, 6);
    $display("dynamic: %h %h %h %h %h %h", d[2], d[3], d[4], d[5], d[6], d[7]);
  end
endmodule
