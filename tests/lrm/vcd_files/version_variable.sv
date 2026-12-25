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

package names;
  string stem_var;
endpackage

// $version shows an expression for the file name unevaluated.
module t;
  logic a = 0;
  initial begin
    names::stem_var = "vcd_files_version_variable";
    $dumpfile({names::stem_var, ".vcd"});
    $dumpvars(0, t);
    #5 a = 1;
    #5 $dumpflush;
    $display("$version has $dumpfile: %0d",
             vcd::version_has("vcd_files_version_variable.vcd", "$dumpfile"));
    $display("$version has the variable: %0d",
             vcd::version_has("vcd_files_version_variable.vcd", "stem_var"));
  end
endmodule
