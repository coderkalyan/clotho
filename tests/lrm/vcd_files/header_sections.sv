`timescale 1ns/1ns

package vcd;  // checks the order of the sections of a VCD file
  bit date, version, timescale;  // seen before the first $scope or $var
  bit definitions;               // a $scope or $var was seen
  bit closed;                    // $enddefinitions was seen
  bit late, early;               // a definition after it, or a value or time before it

  function automatic void skip(int fd);
    string tok;
    while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") ;
  endfunction

  function automatic void scan(string name);
    string tok;
    int fd;
    fd = $fopen(name, "r");
    if (fd == 0) begin $display("no file %s", name); return; end
    while ($fscanf(fd, "%s", tok) == 1)
      case (tok)
        "$date": begin date = !definitions; skip(fd); end
        "$version": begin version = !definitions; skip(fd); end
        "$timescale": begin timescale = !definitions; skip(fd); end
        "$scope", "$upscope", "$var": begin
          definitions = 1;
          if (closed) late = 1;
          skip(fd);
        end
        "$enddefinitions": begin closed = 1; skip(fd); end
        "$comment": skip(fd);
        default: if (!closed) early = 1;
      endcase
    $fclose(fd);
  endfunction
endpackage

// The header comes first, then the definitions, then the values.
module t;
  logic a = 0;
  initial begin
    $dumpfile("vcd_files_header_sections.vcd");
    $dumpvars(0, t);
    #5 a = 1;
    #5 $dumpflush;
    vcd::scan("vcd_files_header_sections.vcd");
    $display("$date before the definitions: %0d", vcd::date);
    $display("$version before the definitions: %0d", vcd::version);
    $display("$timescale before the definitions: %0d", vcd::timescale);
    $display("$enddefinitions present: %0d", vcd::closed);
    $display("definitions after it: %0d", vcd::late);
    $display("values or times before it: %0d", vcd::early);
  end
endmodule
