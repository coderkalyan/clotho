`timescale 1ns/1ns

package vcd;
  // Whether the $version section of the file contains the text, white space aside.
  function automatic bit version_has(string file, string part);
    string tok, version;
    int fd;
    fd = $fopen(file, "r");
    if (fd == 0) return 0;
    while ($fscanf(fd, "%s", tok) == 1 && tok != "$version") ;
    while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") version = {version, tok};
    $fclose(fd);
    for (int i = 0; i + part.len() <= version.len(); i++)
      if (version.substr(i, i + part.len() - 1) == part) return 1;
    return 0;
  endfunction
endpackage

// $version shows the call of $dumpfile with its string literal.
module t;
  logic a = 0;
  initial begin
    $dumpfile("vcd_files_version_literal.vcd");
    $dumpvars(0, t);
    #5 a = 1;
    #5 $dumpflush;
    $display("$version has the call: %0d",
             vcd::version_has("vcd_files_version_literal.vcd",
                              "$dumpfile(\"vcd_files_version_literal.vcd\")"));
  end
endmodule
