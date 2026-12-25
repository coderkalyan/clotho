// The first argument of $fdisplay is a descriptor, not a string such as the file name.
module fdisplay_string_descriptor;
  string name;
  initial $fdisplay(name, "text");
endmodule
