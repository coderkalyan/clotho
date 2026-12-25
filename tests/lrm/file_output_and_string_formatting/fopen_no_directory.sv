// A file that cannot be opened for writing gives zero, for an mcd as for an fd.
module fopen_no_directory;
  integer m, f;

  initial begin
    m = $fopen("file_output_and_string_formatting_fopen_no_directory/none.txt");
    f = $fopen("file_output_and_string_formatting_fopen_no_directory/none.txt", "w");
    $display("mcd %h", m);
    $display("fd %h", f);
  end
endmodule
