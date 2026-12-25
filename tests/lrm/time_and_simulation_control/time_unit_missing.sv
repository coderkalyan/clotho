// If one design element has a time unit and precision, all must have one.
module specified;
  timeunit 1ns / 1ns;
endmodule
module unspecified; specified u(); endmodule
