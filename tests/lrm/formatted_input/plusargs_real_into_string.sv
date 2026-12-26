// 21.6: a real conversion cannot store into a string; there is no conversion from
// real to string, and %s is the conversion that stores text.
module plusargs_real_into_string;
  string s;
  integer code;
  initial code = $value$plusargs("V=%f", s);
endmodule
