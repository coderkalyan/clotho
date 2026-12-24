`timescale 1ns/1ns

package vcd;  // counts the value changes of a VCD file by their format
  int scalars, vectors;

  function automatic void scan(string file);
    string tok;
    int fd;
    fd = $fopen(file, "r");
    if (fd == 0) begin $display("no file %s", file); return; end
    while ($fscanf(fd, "%s", tok) == 1)
      case (tok)
        "$date", "$version", "$comment", "$timescale", "$scope", "$upscope", "$var",
        "$enddefinitions":
          while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") ;
        default:
          if (tok[0] == "b" || tok[0] == "B") begin
            vectors++;
            void'($fscanf(fd, "%s", tok));  // the identifier code
          end else if (tok[0] inside {"0", "1", "x", "X", "z", "Z"}) scalars++;
      endcase
    $fclose(fd);
  endfunction
endpackage

// A variable declared with the range [0:0] is a vector, and dumped like one.
module t;
  logic [0:0] a = 0;
  initial begin
    $dumpfile("vcd_files_one_bit_vector.vcd");
    $dumpvars(0, t);
    #5 a = 1;
    #5 $dumpflush;
    vcd::scan("vcd_files_one_bit_vector.vcd");
    $display("scalar changes: %0d", vcd::scalars);
    $display("vector changes: %0d", vcd::vectors);
  end
endmodule
