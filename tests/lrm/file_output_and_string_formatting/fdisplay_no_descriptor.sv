// $fdisplay needs a descriptor, unlike $display, which can have no argument at all.
module fdisplay_no_descriptor;
  initial $fdisplay();
endmodule
