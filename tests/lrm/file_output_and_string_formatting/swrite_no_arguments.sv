// $swrite with an output variable only produces the empty string and assigns it. In an
// integral variable that is zero.
module swrite_no_arguments;
  string s;
  logic [15:0] v;

  initial begin
    s = "old";
    v = '1;
    $swrite(s);
    $display("string [%s]", s);
    $swrite(v);
    $display("vector %h", v);
  end
endmodule
