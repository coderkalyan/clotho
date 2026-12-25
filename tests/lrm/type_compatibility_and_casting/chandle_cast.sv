// A chandle is type incompatible with every other type, so no cast converts it.
module top;
  chandle c;
  longint i;
  initial begin
    i = longint'(c);
    $display("done");
  end
endmodule
