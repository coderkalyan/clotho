// `__LINE__ is a compiler directive (22.1), so no macro shall have its name
// (22.5.1).
`define __LINE__ 7
module t;
endmodule
