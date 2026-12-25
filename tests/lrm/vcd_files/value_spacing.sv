`timescale 1ns/1ns

package vcd;  // counts the white space inside the vector value changes of a VCD file
  int found;   // vector value changes
  int single;  // those with one white space between the digits and the identifier code

  function automatic bit is_vector(string tok);
    if (tok.len() < 2 || (tok[0] != "b" && tok[0] != "B")) return 0;
    for (int i = 1; i < tok.len(); i++)
      if (!(tok[i] inside {"0", "1", "x", "X", "z", "Z"})) return 0;
    return 1;
  endfunction

  function automatic void scan(string name);
    string line, text, tok;
    bit values;  // past $enddefinitions
    int fd, i, start, gap;
    fd = $fopen(name, "r");
    if (fd == 0) begin $display("no file %s", name); return; end
    while ($fgets(line, fd) != 0) text = {text, line};
    $fclose(fd);
    while (i < text.len()) begin
      while (i < text.len() && text[i] <= 32) i++;
      start = i;
      while (i < text.len() && text[i] > 32) i++;
      tok = text.substr(start, i - 1);
      if (tok == "$enddefinitions") values = 1;
      if (values && is_vector(tok)) begin
        gap = 0;
        while (i < text.len() && text[i] <= 32) begin gap++; i++; end
        while (i < text.len() && text[i] > 32) i++;  // the identifier code
        found++;
        if (gap == 1) single++;
      end
    end
  endfunction
endpackage

// One white space, and no more, separates a vector value from its identifier code.
module t;
  logic [7:0] v = 1;
  initial begin
    $dumpfile("vcd_files_value_spacing.vcd");
    $dumpvars(0, t);
    #5 v = 2;
    #5 v = 200;
    #5 $dumpflush;
    vcd::scan("vcd_files_value_spacing.vcd");
    $display("vector values: %0d", vcd::found);
    $display("with one white space: %0d", vcd::single);
  end
endmodule
