// %u and %z in a format known only at run time. %u writes an x bit as zero. %z writes
// the aval word and then the bval word of s_vpi_vecval, where x is 1 in both. All bytes
// of a word are equal, so the byte order does not matter.
module runtime_unformatted;
  string fmt, s;
  logic [31:0] v;

  initial begin
    v = {4{8'b0x10_0001}};
    fmt = "%u";
    $sformat(s, fmt, v);
    $display("%%u [%s]", s);
    fmt = "%z";
    $sformat(s, fmt, v);
    $display("%%z [%s]", s);
  end
endmodule
