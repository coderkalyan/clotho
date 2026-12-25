// $fclose needs a descriptor, unlike $fflush.
module fclose_no_argument;
  initial $fclose();
endmodule
