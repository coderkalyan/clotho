// 21.3.4.3: a floating-point conversion cannot store into a string; there is no
// conversion from real to string, and %s is the conversion that reads text.
module scan_real_into_string;
  string s;
  integer code;
  initial code = $sscanf("2.5", "%f", s);
endmodule
